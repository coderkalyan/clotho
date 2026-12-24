// Ruling on 10.3.3, step d: a delay expression is evaluated when an update is scheduled. A
// change of the delay alone neither schedules nor moves an update.
module top;
  logic a, v;
  wire w;
  int d = 5;
  assign #d w = a;
  assign #d v = a;
  initial begin
    a = 1'b0;
    #10 a = 1'b1;
    #2 d = 50;
    #2 $display("14 w=%b v=%b", w, v);
    #2 $display("16 w=%b v=%b", w, v);
    #4 a = 1'b0;
    #6 $display("26 w=%b v=%b", w, v);
    #43 $display("69 w=%b v=%b", w, v);
    #2 $display("71 w=%b v=%b", w, v);
  end
endmodule
