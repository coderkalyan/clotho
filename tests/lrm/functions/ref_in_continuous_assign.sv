// 13.4: a function with a ref argument shall not be called outside a procedural
// statement.
module top;
  int v;
  wire [31:0] w;

  function automatic int f(ref int a);
    return a;
  endfunction

  assign w = f(v);

  initial $display("done");
endmodule
