// A.1.2: the source text outside every design element holds no initial procedure.
int v;
initial v = 1;

module top;
  initial $display("done");
endmodule
