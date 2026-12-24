// 24.3.1, 4.9.1: a program's continuous assignment to a design net runs at time
// zero, and in the Reactive region at every change of its source.
module top;
  logic r = 0;
  wire k, m;
  p u();
  initial begin
    #10 r = 1;
    #10 r = 0;
  end
  always @(posedge k) $display("design k rose at %0d", $time);
  always @(m) if ($time > 0) $display("design m=%b", m);
endmodule

program p;
  assign top.k = 1'b1;
  assign top.m = top.r;
  initial begin
    repeat (2) begin
      @(top.r);
      #0 $display("program m=%b", top.m);
    end
    #5;
  end
endprogram
