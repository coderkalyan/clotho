// 28.13: nmos, pmos and cmos pass the strength of their data, except supply, which becomes
// strong before the output meets another driver. The first three lines: supply 1, supply 0
// and pull 0 through one kind of switch.
module top;
  wire (supply1, supply0) su1 = 1'b1, su0 = 1'b0;
  wire (pull1, pull0) pu = 1'b0;
  wire na, nb, nc, pa, pb, pc, ca, cb, cc, w;
  nmos n1 (na, su1, 1'b1);
  nmos n2 (nb, su0, 1'b1);
  nmos n3 (nc, pu, 1'b1);
  pmos p1 (pa, su1, 1'b0);
  pmos p2 (pb, su0, 1'b0);
  pmos p3 (pc, pu, 1'b0);
  cmos c1 (ca, su1, 1'b1, 1'b0);
  cmos c2 (cb, su0, 1'b1, 1'b0);
  cmos c3 (cc, pu, 1'b1, 1'b0);
  nmos n4 (w, su1, 1'b1);
  assign w = 1'b0;
  initial begin
    #1;
    $display("nmos %v %v %v", na, nb, nc);
    $display("pmos %v %v %v", pa, pb, pc);
    $display("cmos %v %v %v", ca, cb, cc);
    $display("supply 1 through nmos against strong 0: %v", w);
  end
endmodule
