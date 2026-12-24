// 25.5, 23.3.3.2: passing an input of the modport as the output argument of a
// task assigns it when the task returns.
interface bus;
  logic [7:0] q, v;
  modport mp (output q, input v);
endinterface

module drive (bus.mp p);
  task fetch(output logic [7:0] x);
    x = 8'h30;
  endtask
  initial begin
    #1 fetch(p.q);
    fetch(p.v); // illegal
  end
endmodule

module top;
  bus b();
  drive u(.p(b));
endmodule
