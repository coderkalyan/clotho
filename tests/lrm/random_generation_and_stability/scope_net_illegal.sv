// 18.12 (Syntax 18-11): an argument is a variable; a net is not one.
module top;
  int a = 5;
  int arr [2];
  wire [31:0] w;
  int ok;
  initial begin
    ok = std::randomize(w) with { a < 6; };
    $display("ok=%0d", ok);
  end
endmodule
