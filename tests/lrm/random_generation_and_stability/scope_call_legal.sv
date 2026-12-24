// 18.12: the legal form of the scope_*_illegal designs, which differ in line 8.
module top;
  int a = 5;
  int arr [2];
  wire [31:0] w;
  int ok;
  initial begin
    ok = std::randomize(a) with { a < 5; };
    $display("ok=%0d", ok);
  end
endmodule
