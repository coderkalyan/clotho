// 25.5, 25.5.1: a module can write what its modport lists as output, directly
// or as the output argument of a task, and can read back what it wrote.
interface bus;
  logic [7:0] q, r;
  modport mp (output q, r);
endinterface

module drive (bus.mp p);
  task fetch(output logic [7:0] x);
    x = 8'h30;
  endtask
  initial begin
    #1 p.q = 8'h05;
    p.q = p.q + 8'h01;
    fetch(p.r);
    #1 $display("module sees %h %h", p.q, p.r);
  end
endmodule

module top;
  bus b();
  drive u(.p(b));
  initial #3 $display("instance has %h %h", b.q, b.r);
endmodule
