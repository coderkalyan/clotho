// One port can contain an input and an output.
module mixed_direction(.p({a, e}));
  input a;
  output e;
  assign e = ~a;
endmodule

module top;
  logic d;
  wire [1:0] w;
  assign w[1] = d;
  mixed_direction u(.p(w));
  initial begin
    d = 1'b1;
    #1;
    $display("%b", w);
    d = 1'b0;
    #1;
    $display("%b", w);
  end
endmodule
