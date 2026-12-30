// 18.12: a parameter is not a variable.
module top;
  parameter int P = 1;
  int ok;
  initial begin
    ok = std::randomize(P);
    $display("ok=%0d", ok);
  end
endmodule
