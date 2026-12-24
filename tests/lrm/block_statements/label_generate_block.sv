// A label before a generate begin-end block names it.
module m;
  if (1)
    g: begin
      int v = 3;
    end : g
  initial $display("%0d", m.g.v);
endmodule
