// Each instance has its own delay and its own pending update.
module dly #(parameter D = 1) (input logic i, output wire logic o);
  assign #D o = i;
endmodule

module top;
  logic a, b;
  wire oa, ob;
  dly #(.D(4)) ua(.i(a), .o(oa));
  dly #(.D(8)) ub(.i(b), .o(ob));
  initial begin
    a = 1'b0; b = 1'b0;
    #20 a = 1'b1;
    #2 b = 1'b1;
    #1 a = 1'b0;
    #6 $display("29 oa=%b ob=%b", oa, ob);
    #2 $display("31 oa=%b ob=%b", oa, ob);
    a = 1'b1;
    #3 $display("34 oa=%b ob=%b", oa, ob);
    #2 $display("36 oa=%b ob=%b", oa, ob);
  end
endmodule
