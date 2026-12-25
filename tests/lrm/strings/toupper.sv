// toupper() and tolower() return a converted copy; only letters change.
module t;
  string s, u;
  initial begin
    s = "aZ09@[_{z";
    u = s.toupper();
    $display("toupper [%s]", u);
    $display("source [%s]", s);
    s = "Az09@[_{Z";
    u = s.tolower();
    $display("tolower [%s]", u);
    $display("source [%s]", s);
  end
endmodule
