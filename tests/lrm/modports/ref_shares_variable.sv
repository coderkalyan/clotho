// 25.5.1, 23.3.3.2: a variable listed as ref is the variable of the interface
// itself, so several modules can write it and a write is visible at once.
interface bus;
  logic [7:0] v;
  modport mp (ref v);
endinterface

module first (bus.mp p);
  initial begin
    #1 p.v = 8'h11;
    $display("first wrote: instance has %h", top.b.v);
  end
endmodule

module second (bus.mp p);
  initial begin
    #2 $display("second reads %h", p.v);
    p.v = p.v + 8'h01;
    $display("second wrote: instance has %h", top.b.v);
  end
endmodule

module top;
  bus b();
  first u1(.p(b));
  second u2(.p(b));
endmodule
