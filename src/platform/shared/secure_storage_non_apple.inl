// Included inside namespace nativeapi after the non-Apple platform Impl.
// Fail before touching a service that may prompt. DPAPI explicitly forbids UI.
void SecureStorage::SetInteractionAllowed(bool is_interaction_allowed) {
  pimpl_->interaction_allowed.store(is_interaction_allowed);
}

bool SecureStorage::IsInteractionAllowed() const {
  return pimpl_->interaction_allowed.load();
}

void SecureStorage::SetAccessibility(SecureStorageAccessibility accessibility) {
  pimpl_->SetAccessibility(accessibility);
}

SecureStorageAccessibility SecureStorage::GetAccessibility() const {
  return pimpl_->GetAccessibility();
}

bool SecureStorage::Set(const std::string& key, const std::string& value) {
  if (!Impl::kSupportsSilentAccess && !IsInteractionAllowed())
    return false;
  return pimpl_->Set(key, value);
}

SecureReadResult SecureStorage::Read(const std::string& key) const {
  if (!Impl::kSupportsSilentAccess && !IsInteractionAllowed())
    return {SecureStorageStatus::Unsupported, {}};
  return pimpl_->Read(key);
}

bool SecureStorage::Remove(const std::string& key) {
  if (!Impl::kSupportsSilentAccess && !IsInteractionAllowed())
    return false;
  return pimpl_->Remove(key);
}

bool SecureStorage::Clear() {
  if (!Impl::kSupportsSilentAccess && !IsInteractionAllowed())
    return false;
  return pimpl_->Clear();
}

bool SecureStorage::Contains(const std::string& key) const {
  if (!Impl::kSupportsSilentAccess && !IsInteractionAllowed())
    return false;
  return pimpl_->Contains(key);
}

std::vector<std::string> SecureStorage::GetKeys() const {
  if (!Impl::kSupportsSilentAccess && !IsInteractionAllowed())
    return {};
  return pimpl_->GetKeys();
}

std::map<std::string, std::string> SecureStorage::GetAll() const {
  if (!Impl::kSupportsSilentAccess && !IsInteractionAllowed())
    return {};
  return pimpl_->GetAll();
}

std::string SecureStorage::GetScope() const {
  return pimpl_->GetScope();
}
