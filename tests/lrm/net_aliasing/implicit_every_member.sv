// Every member may be implicit; none has to be declared.
module top;
  alias p = q;
  assign q = 1'b1;

  initial begin
    #1 $display("p=%b q=%b", p, q);
    $finish;
  end
endmodule
