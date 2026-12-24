// 25.5, 25.7.4: a variable listed as output is the interface's own variable. It
// can have an initializer, several modules can list it and write it, and a write
// is visible at once under every name, an input of the modport included.
interface bus;
  logic [7:0] q = 8'h10;
  modport mp (output q, input .R(q));
endinterface

module device (bus.mp p);
  logic [7:0] live;
  task write(input logic [7:0] v);
    p.q = v;
    live = p.R;
  endtask
endmodule

module top;
  bus b();
  device u1(.p(b));
  device u2(.p(b));
  initial begin
    #1 $display("initializer: %h", b.q);
    u1.write(8'h21);
    $display("first module wrote: %h, its input reads %h", b.q, u1.live);
    u2.write(8'h32);
    $display("second module wrote: %h, its input reads %h", b.q, u2.live);
    b.q = 8'h43;
    #1 $display("top wrote: %h", b.q);
  end
endmodule
