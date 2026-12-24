// 18.12: without arguments and without constraints the call changes no variable
// and returns 1. Neither the module's variable nor the block's is random.
module top;
  int a = 1;

  initial begin
    int b, ok;
    b = 2;
    ok = std::randomize();
    $display("ok=%0d a=%0d b=%0d", ok, a, b);
  end
endmodule
