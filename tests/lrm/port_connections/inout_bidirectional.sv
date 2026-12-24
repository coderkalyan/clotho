// 23.3.3: an inout port is a transistor between the nets, so drivers on either
// side reach both and conflict on both.
module child(inout wire p, input en, input d);
  assign p = en ? d : 1'bz;
endmodule

module top;
  logic oen = 1'b0, od = 1'b0, ien = 1'b0, id = 1'b1;
  wire w;
  assign w = oen ? od : 1'bz;
  child c(w, ien, id);

  initial begin
    #1 $display("none %b %b", w, c.p);
    oen = 1'b1;
    #1 $display("outside %b %b", w, c.p);
    ien = 1'b1;
    #1 $display("both %b %b", w, c.p);
    oen = 1'b0;
    #1 $display("inside %b %b", w, c.p);
  end
endmodule
