// 18.7, footnote 43: a scope randomize takes no identifier list after with.
module top;
  int a = 5;
  int arr [2];
  wire [31:0] w;
  int ok;
  initial begin
    ok = std::randomize(a) with (a) { a < 5; };
    $display("ok=%0d", ok);
  end
endmodule
