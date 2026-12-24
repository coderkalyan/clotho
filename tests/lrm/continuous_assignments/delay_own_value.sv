// Ruling on 10.3.3, steps c and d: "the current left-hand side value" is the value this
// assignment drives, not the value of the net, which another driver or a force may decide.
module top;
  logic a, en;
  wire w, f;
  assign #5 w = a;
  assign (supply1, supply0) w = en ? 1'b1 : 1'bz;
  assign #5 f = a;
  initial begin
    a = 1'b0; en = 1'b1;
    #8 force f = 1'b1;
    #2 a = 1'b1;
    #10 en = 1'b0;
    release f;
    #10;
    $display("after a stronger driver  %b", w);
    $display("after a force            %b", f);
  end
endmodule
