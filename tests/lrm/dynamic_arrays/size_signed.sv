// 7.5.2: size() returns int, a signed type, so arithmetic and comparison are signed.
module test;
  int d[];
  initial begin
    d = new[2];
    $display("%0d", d.size() - 5);
    $display("%b", d.size() > -1);
  end
endmodule
