class OFSClient {
    constructor() {
        this.baseURL = 'http://localhost:8080';
        this.sessionId = null;
        this.currentUser = null;
        this.currentPath = '/';
        this.requestId = 0;
        
        this.init();
    }
    
    init() {
        if (document.getElementById('login-screen').classList.contains('active')) {
            this.initLoginScreen();
        }
    }
    
    initLoginScreen() {
        const loginForm = document.getElementById('login-form');
        loginForm.addEventListener('submit', (e) => {
            e.preventDefault();
            this.handleLogin();
        });
    }
    
    initMainScreen() {
        document.getElementById('logout-btn').addEventListener('click', () => this.handleLogout());
        document.getElementById('stats-btn').addEventListener('click', () => this.showStats());
        document.getElementById('create-file-btn').addEventListener('click', () => this.showCreateFileModal());
        document.getElementById('create-dir-btn').addEventListener('click', () => this.showCreateDirModal());
        document.getElementById('refresh-btn').addEventListener('click', () => this.loadFiles(this.currentPath));
        
        const navItems = document.querySelectorAll('.nav-item');
        navItems.forEach(item => {
            item.addEventListener('click', () => {
                const view = item.getAttribute('data-view');
                this.switchView(view);
            });
        });
        
        document.querySelector('.modal-close').addEventListener('click', () => this.closeModal());
        document.getElementById('modal').addEventListener('click', (e) => {
            if (e.target.id === 'modal') {
                this.closeModal();
            }
        });
        
        const usersNav = document.getElementById('users-nav');
        if (this.currentUser && this.currentUser.role === 'admin') {
            usersNav.style.display = 'flex';
        } else {
            usersNav.style.display = 'none';
        }
        
        this.loadFiles('/');
    }
    
    generateRequestId() {
        this.requestId++;
        return `req_${Date.now()}_${this.requestId}`;
    }
    
    async sendRequest(operation, parameters) {
        const request = {
            operation: operation,
            session_id: this.sessionId,
            parameters: parameters || {},
            request_id: this.generateRequestId()
        };
        
        try {
            const response = await fetch(this.baseURL, {
                method: 'POST',
                headers: {
                    'Content-Type': 'application/json'
                },
                body: JSON.stringify(request)
            });
            
            const data = await response.json();
            return data;
        } catch (error) {
            console.error('Request failed:', error);
            this.showToast('Connection error: ' + error.message, 'error');
            return null;
        }
    }
    
    async handleLogin() {
        const username = document.getElementById('username').value;
        const password = document.getElementById('password').value;
        
        const request = {
            operation: 'user_login',
            parameters: {
                username: username,
                password: password
            },
            request_id: this.generateRequestId()
        };
        
        try {
            const response = await fetch(this.baseURL, {
                method: 'POST',
                headers: {
                    'Content-Type': 'application/json'
                },
                body: JSON.stringify(request)
            });
            
            const data = await response.json();
            
            if (data.status === 'success') {
                this.sessionId = data.data.session_id;
                this.currentUser = {
                    username: data.data.username,
                    role: data.data.role
                };
                
                document.getElementById('login-screen').classList.remove('active');
                document.getElementById('main-screen').classList.add('active');
                
                document.getElementById('user-info').textContent = `${this.currentUser.username} (${this.currentUser.role})`;
                
                this.initMainScreen();
                this.showToast('Login successful!', 'success');
            } else {
                document.getElementById('login-error').textContent = data.error_message;
                document.getElementById('login-error').classList.add('active');
            }
        } catch (error) {
            document.getElementById('login-error').textContent = 'Connection error: ' + error.message;
            document.getElementById('login-error').classList.add('active');
        }
    }
    
    async handleLogout() {
        await this.sendRequest('user_logout', {});
        
        this.sessionId = null;
        this.currentUser = null;
        this.currentPath = '/';
        
        document.getElementById('main-screen').classList.remove('active');
        document.getElementById('login-screen').classList.add('active');
        
        document.getElementById('username').value = '';
        document.getElementById('password').value = '';
        document.getElementById('login-error').classList.remove('active');
        
        this.showToast('Logged out successfully', 'success');
    }
    
    switchView(view) {
        document.querySelectorAll('.nav-item').forEach(item => item.classList.remove('active'));
        document.querySelectorAll('.view').forEach(v => v.classList.remove('active'));
        
        document.querySelector(`[data-view="${view}"]`).classList.add('active');
        document.getElementById(`${view}-view`).classList.add('active');
        
        if (view === 'files') {
            this.loadFiles(this.currentPath);
        } else if (view === 'users') {
            this.loadUsers();
        }
    }
    
    async loadFiles(path) {
        this.currentPath = path;
        
        const fileList = document.getElementById('file-list');
        fileList.innerHTML = '<div class="loading">Loading files...</div>';
        
        this.updateBreadcrumb(path);
        
        const response = await this.sendRequest('dir_list', { path: path });
        
        if (response && response.status === 'success') {
            const entries = response.data.entries || [];
            
            if (entries.length === 0) {
                fileList.innerHTML = `
                    <div class="empty-state">
                        <svg viewBox="0 0 64 64">
                            <path d="M8 16h20l4 4h24v32H8z" fill="none" stroke="currentColor" stroke-width="2"/>
                        </svg>
                        <p>This folder is empty</p>
                    </div>
                `;
            } else {
                fileList.innerHTML = '';
                
                entries.forEach(entry => {
                    const item = this.createFileItem(entry);
                    fileList.appendChild(item);
                });
            }
        } else {
            fileList.innerHTML = '<div class="empty-state"><p>Failed to load files</p></div>';
            if (response) {
                this.showToast(response.error_message, 'error');
            }
        }
    }
    
    createFileItem(entry) {
        const div = document.createElement('div');
        div.className = 'file-item';
        
        const isDir = entry.type === 'directory';
        const icon = isDir ? 
            '<svg width="24" height="24" viewBox="0 0 24 24"><path d="M4 6h7l2 2h7v10H4z" fill="currentColor"/></svg>' :
            '<svg width="24" height="24" viewBox="0 0 24 24"><path d="M6 2h8l4 4v12a2 2 0 01-2 2H6a2 2 0 01-2-2V4a2 2 0 012-2z" fill="none" stroke="currentColor" stroke-width="2"/></svg>';
        
        const size = isDir ? '-' : this.formatSize(entry.size);
        const date = new Date(entry.modified_time * 1000).toLocaleString();
        
        div.innerHTML = `
            <div class="file-info">
                <div class="file-icon ${isDir ? 'directory' : 'file'}">
                    ${icon}
                </div>
                <div class="file-details">
                    <div class="file-name ${isDir ? 'clickable' : ''}" data-name="${entry.name}" data-type="${entry.type}">
                        ${entry.name}
                    </div>
                    <div class="file-meta">
                        ${size} • ${entry.owner} • ${date}
                    </div>
                </div>
            </div>
            <div class="file-actions">
                ${!isDir ? '<button class="btn btn-small btn-secondary read-btn" data-name="' + entry.name + '">Read</button>' : ''}
                ${!isDir ? '<button class="btn btn-small btn-primary edit-btn" data-name="' + entry.name + '">Edit</button>' : ''}
                <button class="btn btn-small btn-danger delete-btn" data-name="${entry.name}" data-type="${entry.type}">Delete</button>
            </div>
        `;
        
        const nameElement = div.querySelector('.file-name');
        if (isDir) {
            nameElement.addEventListener('click', () => {
                const newPath = this.currentPath === '/' ? `/${entry.name}` : `${this.currentPath}/${entry.name}`;
                this.loadFiles(newPath);
            });
        }
        
        const readBtn = div.querySelector('.read-btn');
        if (readBtn) {
            readBtn.addEventListener('click', () => this.readFile(entry.name));
        }
        
        const editBtn = div.querySelector('.edit-btn');
        if (editBtn) {
            editBtn.addEventListener('click', () => this.editFile(entry.name));
        }
        
        const deleteBtn = div.querySelector('.delete-btn');
        deleteBtn.addEventListener('click', () => this.deleteItem(entry.name, entry.type));
        
        return div;
    }
    
    updateBreadcrumb(path) {
        const breadcrumb = document.querySelector('.breadcrumb');
        breadcrumb.innerHTML = '';
        
        if (path === '/') {
            const item = document.createElement('span');
            item.className = 'breadcrumb-item';
            item.textContent = '/';
            item.setAttribute('data-path', '/');
            item.addEventListener('click', () => this.loadFiles('/'));
            breadcrumb.appendChild(item);
        } else {
            const parts = path.split('/').filter(p => p);
            
            const root = document.createElement('span');
            root.className = 'breadcrumb-item';
            root.textContent = '/';
            root.setAttribute('data-path', '/');
            root.addEventListener('click', () => this.loadFiles('/'));
            breadcrumb.appendChild(root);
            
            let currentPath = '';
            parts.forEach((part, index) => {
                currentPath += '/' + part;
                const item = document.createElement('span');
                item.className = 'breadcrumb-item';
                item.textContent = part;
                item.setAttribute('data-path', currentPath);
                const pathCopy = currentPath;
                item.addEventListener('click', () => this.loadFiles(pathCopy));
                breadcrumb.appendChild(item);
            });
        }
    }
    
    showCreateFileModal() {
        const modal = document.getElementById('modal');
        const modalTitle = document.getElementById('modal-title');
        const modalBody = document.getElementById('modal-body');
        const modalFooter = document.getElementById('modal-footer');
        
        modalTitle.textContent = 'Create New File';
        modalBody.innerHTML = `
            <form id="create-file-form">
                <div class="form-group">
                    <label for="file-name">File Name</label>
                    <input type="text" id="file-name" name="file-name" placeholder="example.txt" maxlength="10" required>
                </div>
                <div class="form-group">
                    <label for="file-content">Content</label>
                    <textarea id="file-content" name="file-content" placeholder="Enter file content..."></textarea>
                </div>
            </form>
        `;
        modalFooter.innerHTML = `
            <button class="btn btn-secondary" onclick="ofsClient.closeModal()">Cancel</button>
            <button class="btn btn-primary" onclick="ofsClient.createFile()">Create</button>
        `;
        
        modal.classList.add('active');
    }
    
    async createFile() {
        const fileName = document.getElementById('file-name').value.trim();
        const fileContent = document.getElementById('file-content').value;
        
        if (!fileName) {
            this.showToast('File name is required', 'error');
            return;
        }
        
        if (fileName.length > 10) {
            this.showToast('File name must be 10 characters or less', 'error');
            return;
        }
        
        const filePath = this.currentPath === '/' ? `/${fileName}` : `${this.currentPath}/${fileName}`;
        
        const response = await this.sendRequest('file_create', {
            path: filePath,
            content: fileContent
        });
        
        if (response && response.status === 'success') {
            this.showToast('File created successfully', 'success');
            this.closeModal();
            this.loadFiles(this.currentPath);
        } else {
            this.showToast(response ? response.error_message : 'Failed to create file', 'error');
        }
    }
    
    showCreateDirModal() {
        const modal = document.getElementById('modal');
        const modalTitle = document.getElementById('modal-title');
        const modalBody = document.getElementById('modal-body');
        const modalFooter = document.getElementById('modal-footer');
        
        modalTitle.textContent = 'Create New Folder';
        modalBody.innerHTML = `
            <form id="create-dir-form">
                <div class="form-group">
                    <label for="dir-name">Folder Name</label>
                    <input type="text" id="dir-name" name="dir-name" placeholder="my-folder" maxlength="10" required>
                </div>
            </form>
        `;
        modalFooter.innerHTML = `
            <button class="btn btn-secondary" onclick="ofsClient.closeModal()">Cancel</button>
            <button class="btn btn-primary" onclick="ofsClient.createDirectory()">Create</button>
        `;
        
        modal.classList.add('active');
    }
    
    async createDirectory() {
        const dirName = document.getElementById('dir-name').value.trim();
        
        if (!dirName) {
            this.showToast('Folder name is required', 'error');
            return;
        }
        
        if (dirName.length > 10) {
            this.showToast('Folder name must be 10 characters or less', 'error');
            return;
        }
        
        const dirPath = this.currentPath === '/' ? `/${dirName}` : `${this.currentPath}/${dirName}`;
        
        const response = await this.sendRequest('dir_create', {
            path: dirPath
        });
        
        if (response && response.status === 'success') {
            this.showToast('Folder created successfully', 'success');
            this.closeModal();
            this.loadFiles(this.currentPath);
        } else {
            this.showToast(response ? response.error_message : 'Failed to create folder', 'error');
        }
    }
    
    async readFile(fileName) {
        const filePath = this.currentPath === '/' ? `/${fileName}` : `${this.currentPath}/${fileName}`;
        
        const response = await this.sendRequest('file_read', {
            path: filePath
        });
        
        if (response && response.status === 'success') {
            const modal = document.getElementById('modal');
            const modalTitle = document.getElementById('modal-title');
            const modalBody = document.getElementById('modal-body');
            const modalFooter = document.getElementById('modal-footer');
            
            modalTitle.textContent = `Reading: ${fileName}`;
            modalBody.innerHTML = `
                <div class="form-group">
                    <label>Content:</label>
                    <textarea readonly style="min-height: 300px; font-family: 'Courier New', monospace;">${response.data.content}</textarea>
                </div>
                <div class="form-group">
                    <label>Size: ${this.formatSize(response.data.size)}</label>
                </div>
            `;
            modalFooter.innerHTML = `
                <button class="btn btn-primary" onclick="ofsClient.closeModal()">Close</button>
            `;
            
            modal.classList.add('active');
        } else {
            this.showToast(response ? response.error_message : 'Failed to read file', 'error');
        }
    }
    
    async editFile(fileName) {
        const filePath = this.currentPath === '/' ? `/${fileName}` : `${this.currentPath}/${fileName}`;
        
        const response = await this.sendRequest('file_read', {
            path: filePath
        });
        
        if (response && response.status === 'success') {
            const modal = document.getElementById('modal');
            const modalTitle = document.getElementById('modal-title');
            const modalBody = document.getElementById('modal-body');
            const modalFooter = document.getElementById('modal-footer');
            
            modalTitle.textContent = `Editing: ${fileName}`;
            modalBody.innerHTML = `
                <div class="form-group">
                    <label for="edit-content">Content:</label>
                    <textarea id="edit-content" style="min-height: 300px; font-family: 'Courier New', monospace;">${response.data.content}</textarea>
                </div>
                <div class="form-group">
                    <label for="edit-index">Write at index (0-based):</label>
                    <input type="number" id="edit-index" value="0" min="0">
                </div>
            `;
            modalFooter.innerHTML = `
                <button class="btn btn-secondary" onclick="ofsClient.closeModal()">Cancel</button>
                <button class="btn btn-warning" onclick="ofsClient.truncateFile('${fileName}')">Truncate</button>
                <button class="btn btn-primary" onclick="ofsClient.saveFileEdit('${fileName}')">Save</button>
            `;
            
            modal.classList.add('active');
        } else {
            this.showToast(response ? response.error_message : 'Failed to read file', 'error');
        }
    }
    
    async saveFileEdit(fileName) {
        const content = document.getElementById('edit-content').value;
        const index = parseInt(document.getElementById('edit-index').value) || 0;
        
        const filePath = this.currentPath === '/' ? `/${fileName}` : `${this.currentPath}/${fileName}`;
        
        const response = await this.sendRequest('file_edit', {
            path: filePath,
            content: content,
            index: index
        });
        
        if (response && response.status === 'success') {
            this.showToast('File updated successfully', 'success');
            this.closeModal();
            this.loadFiles(this.currentPath);
        } else {
            this.showToast(response ? response.error_message : 'Failed to update file', 'error');
        }
    }
    
    async truncateFile(fileName) {
        if (!confirm(`Truncate ${fileName}? This will clear the file and write "siruamr".`)) {
            return;
        }
        
        const filePath = this.currentPath === '/' ? `/${fileName}` : `${this.currentPath}/${fileName}`;
        
        const response = await this.sendRequest('file_truncate', {
            path: filePath
        });
        
        if (response && response.status === 'success') {
            this.showToast('File truncated successfully', 'success');
            this.closeModal();
            this.loadFiles(this.currentPath);
        } else {
            this.showToast(response ? response.error_message : 'Failed to truncate file', 'error');
        }
    }
    
    async deleteItem(name, type) {
        const itemType = type === 'directory' ? 'folder' : 'file';
        if (!confirm(`Delete this ${itemType}: ${name}?`)) {
            return;
        }
        
        const itemPath = this.currentPath === '/' ? `/${name}` : `${this.currentPath}/${name}`;
        
        const operation = type === 'directory' ? 'dir_delete' : 'file_delete';
        const response = await this.sendRequest(operation, {
            path: itemPath
        });
        
        if (response && response.status === 'success') {
            this.showToast(`${itemType} deleted successfully`, 'success');
            this.loadFiles(this.currentPath);
        } else {
            this.showToast(response ? response.error_message : `Failed to delete ${itemType}`, 'error');
        }
    }
    
    async loadUsers() {
        const userList = document.getElementById('user-list');
        userList.innerHTML = '<div class="loading">Loading users...</div>';
        
        const response = await this.sendRequest('user_list', {});
        
        if (response && response.status === 'success') {
            const users = response.data.users || [];
            
            if (users.length === 0) {
                userList.innerHTML = '<div class="empty-state"><p>No users found</p></div>';
            } else {
                userList.innerHTML = '';
                
                users.forEach(user => {
                    const item = this.createUserItem(user);
                    userList.appendChild(item);
                });
            }
        } else {
            userList.innerHTML = '<div class="empty-state"><p>Failed to load users</p></div>';
            if (response) {
                this.showToast(response.error_message, 'error');
            }
        }
        
        const createUserBtn = document.getElementById('create-user-btn');
        if (!createUserBtn.hasListener) {
            createUserBtn.addEventListener('click', () => this.showCreateUserModal());
            createUserBtn.hasListener = true;
        }
    }
    
    createUserItem(user) {
        const div = document.createElement('div');
        div.className = 'user-item';
        
        const createdDate = new Date(user.created_time * 1000).toLocaleString();
        const lastLogin = user.last_login ? new Date(user.last_login * 1000).toLocaleString() : 'Never';
        
        div.innerHTML = `
            <div class="user-info-detail">
                <div class="file-icon">
                    <svg width="24" height="24" viewBox="0 0 24 24">
                        <circle cx="12" cy="8" r="4" fill="none" stroke="currentColor" stroke-width="2"/>
                        <path d="M4 20c0-4 3-6 8-6s8 2 8 6" fill="none" stroke="currentColor" stroke-width="2"/>
                    </svg>
                </div>
                <div class="file-details">
                    <div class="file-name">${user.username}</div>
                    <div class="file-meta">
                        Role: ${user.role} • Created: ${createdDate} • Last Login: ${lastLogin}
                    </div>
                </div>
            </div>
            <div class="user-actions">
                ${user.username !== this.currentUser.username ? '<button class="btn btn-small btn-danger" onclick="ofsClient.deleteUser(\'' + user.username + '\')">Delete</button>' : ''}
            </div>
        `;
        
        return div;
    }
    
    showCreateUserModal() {
        const modal = document.getElementById('modal');
        const modalTitle = document.getElementById('modal-title');
        const modalBody = document.getElementById('modal-body');
        const modalFooter = document.getElementById('modal-footer');
        
        modalTitle.textContent = 'Create New User';
        modalBody.innerHTML = `
            <form id="create-user-form">
                <div class="form-group">
                    <label for="new-username">Username</label>
                    <input type="text" id="new-username" name="new-username" placeholder="username" required>
                </div>
                <div class="form-group">
                    <label for="new-password">Password</label>
                    <input type="password" id="new-password" name="new-password" placeholder="password" required>
                </div>
                <div class="form-group">
                    <label for="new-role">Role</label>
                    <select id="new-role" name="new-role">
                        <option value="normal">Normal User</option>
                        <option value="admin">Administrator</option>
                    </select>
                </div>
            </form>
        `;
        modalFooter.innerHTML = `
            <button class="btn btn-secondary" onclick="ofsClient.closeModal()">Cancel</button>
            <button class="btn btn-primary" onclick="ofsClient.createUser()">Create</button>
        `;
        
        modal.classList.add('active');
    }
    
    async createUser() {
        const username = document.getElementById('new-username').value.trim();
        const password = document.getElementById('new-password').value;
        const role = document.getElementById('new-role').value;
        
        if (!username || !password) {
            this.showToast('Username and password are required', 'error');
            return;
        }
        
        const response = await this.sendRequest('user_create', {
            username: username,
            password: password,
            role: role
        });
        
        if (response && response.status === 'success') {
            this.showToast('User created successfully', 'success');
            this.closeModal();
            this.loadUsers();
        } else {
            this.showToast(response ? response.error_message : 'Failed to create user', 'error');
        }
    }
    
    async deleteUser(username) {
        if (!confirm(`Delete user: ${username}?`)) {
            return;
        }
        
        const response = await this.sendRequest('user_delete', {
            username: username
        });
        
        if (response && response.status === 'success') {
            this.showToast('User deleted successfully', 'success');
            this.loadUsers();
        } else {
            this.showToast(response ? response.error_message : 'Failed to delete user', 'error');
        }
    }
    
    async showStats() {
        const response = await this.sendRequest('get_stats', {});
        
        if (response && response.status === 'success') {
            const stats = response.data;
            
            const modal = document.getElementById('modal');
            const modalTitle = document.getElementById('modal-title');
            const modalBody = document.getElementById('modal-body');
            const modalFooter = document.getElementById('modal-footer');
            
            modalTitle.textContent = 'File System Statistics';
            modalBody.innerHTML = `
                <div class="stats-grid">
                    <div class="stat-card">
                        <div class="stat-value">${this.formatSize(stats.total_size)}</div>
                        <div class="stat-label">Total Size</div>
                    </div>
                    <div class="stat-card">
                        <div class="stat-value">${this.formatSize(stats.used_space)}</div>
                        <div class="stat-label">Used Space</div>
                    </div>
                    <div class="stat-card">
                        <div class="stat-value">${this.formatSize(stats.free_space)}</div>
                        <div class="stat-label">Free Space</div>
                    </div>
                    <div class="stat-card">
                        <div class="stat-value">${stats.total_files}</div>
                        <div class="stat-label">Total Files</div>
                    </div>
                    <div class="stat-card">
                        <div class="stat-value">${stats.total_directories}</div>
                        <div class="stat-label">Total Directories</div>
                    </div>
                    <div class="stat-card">
                        <div class="stat-value">${stats.total_users}</div>
                        <div class="stat-label">Total Users</div>
                    </div>
                    <div class="stat-card">
                        <div class="stat-value">${stats.active_sessions}</div>
                        <div class="stat-label">Active Sessions</div>
                    </div>
                    <div class="stat-card">
                        <div class="stat-value">${stats.fragmentation.toFixed(1)}%</div>
                        <div class="stat-label">Fragmentation</div>
                    </div>
                </div>
            `;
            modalFooter.innerHTML = `
                <button class="btn btn-primary" onclick="ofsClient.closeModal()">Close</button>
            `;
            
            modal.classList.add('active');
        } else {
            this.showToast(response ? response.error_message : 'Failed to get statistics', 'error');
        }
    }
    
    closeModal() {
        document.getElementById('modal').classList.remove('active');
    }
    
    showToast(message, type) {
        const toast = document.getElementById('toast');
        toast.textContent = message;
        toast.className = `toast ${type} active`;
        
        setTimeout(() => {
            toast.classList.remove('active');
        }, 3000);
    }
    
    formatSize(bytes) {
        if (bytes === 0) return '0 B';
        const k = 1024;
        const sizes = ['B', 'KB', 'MB', 'GB'];
        const i = Math.floor(Math.log(bytes) / Math.log(k));
        return Math.round((bytes / Math.pow(k, i)) * 100) / 100 + ' ' + sizes[i];
    }
}

const ofsClient = new OFSClient();