// 16.3: a simple immediate assertion is a procedural statement, not a module item.
module top;
  logic a = 1;
  assert (a) else $display("fail");
  initial $display("done");
endmodule
