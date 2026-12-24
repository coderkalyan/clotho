// 18.12 (Syntax 18-11): an argument is the name of a variable, not an expression.
module top;
  int a = 5;
  int arr [2];
  wire [31:0] w;
  int ok;
  initial begin
    ok = std::randomize(a + 1) with { a < 5; };
    $display("ok=%0d", ok);
  end
endmodule
