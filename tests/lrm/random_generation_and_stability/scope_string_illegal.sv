// 18.12, 18.4: a string is not of an integral or real type.
module top;
  string s;
  int ok;
  initial begin
    ok = std::randomize(s);
    $display("ok=%0d", ok);
  end
endmodule
