// 24.3.1, 24.3.2, 4.9.1: a change made by the design reaches a net shared with a
// program port in the Active region, and a program's input port in the Reactive
// region, so the port sees only the settled value of the time slot.
module top;
  logic r = 0, d = 0;
  wire w;
  assign w = r;
  p1 u1(w);
  p2 u2(d);
  initial begin
    #5 r = 1;
    #0 $display("shared net w=%b", w);
    #5 d = 1;
    d <= 0;
  end
endmodule

program p1(output wire o);
  assign o = 1'bz;
endprogram

program p2(input logic a);
  initial begin
    fork
      begin
        @(posedge a);
        $display("input port rose");
      end
      #20 $display("input port settled");
    join_any
  end
endprogram
