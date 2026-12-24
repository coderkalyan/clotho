// 25.10: an item the modport does not list is not accessible through the port.
interface bus;
  logic [7:0] listed = 8'h11, hidden = 8'h22;
  modport mp (input listed);
endinterface

module show (bus.mp p);
  initial #1 $display("%h", p.hidden); // illegal
endmodule

module top;
  bus b();
  show u(.p(b));
endmodule
