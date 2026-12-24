// 18.7, footnote 43: null is illegal as the argument of a scope randomize.
module top;
  int a = 5;
  int arr [2];
  wire [31:0] w;
  int ok;
  initial begin
    ok = std::randomize(null) with { a < 5; };
    $display("ok=%0d", ok);
  end
endmodule
