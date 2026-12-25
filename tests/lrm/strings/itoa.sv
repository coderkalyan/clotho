// itoa() replaces the whole string with the signed decimal representation.
module t;
  string s;
  initial begin
    s = "previous text";
    s.itoa(42);
    $display("positive [%s] %0d", s, s.len());
    s.itoa(-5);
    $display("negative [%s] %0d", s, s.len());
    s.itoa(32'h80000000);
    $display("lowest [%s] %0d", s, s.len());
    s.itoa(0);
    $display("zero [%s] %0d", s, s.len());
  end
endmodule
