// 25.9, 10.6.1, 10.6.2, 4.9.4: writes that reach a forced or assigned interface variable
// through a virtual interface are overridden, whether a nonblocking one was made before
// the force or during it. The same writes to another instance of the interface land.
interface bus_if (input logic clk);
  logic [7:0] q = 8'd0;
  logic [7:0] r = 8'd0;

  task write(input logic [7:0] x);
    q = x;
  endtask

  task stage(input logic [7:0] x);
    q <= x;
  endtask

  always @(posedge clk) q <= 8'd6;
endinterface

package drv_pkg;
  class driver;
    virtual bus_if vif;

    function new(virtual bus_if v);
      vif = v;
    endfunction

    task write(input logic [7:0] x);
      vif.q = x;
    endtask

    task stage(input logic [7:0] x);
      vif.q <= x;
    endtask
  endclass
endpackage

module top;
  logic clk = 1'b0;

  bus_if b1 (clk);
  bus_if b2 (clk);
  virtual bus_if vif;
  drv_pkg::driver d1;
  drv_pkg::driver d2;

  initial begin
    d1 = new(b1);
    d2 = new(b2);

    #1 vif = b1;
    vif.q <= 8'd10;
    vif = b2;
    vif.q <= 8'd10;
    force b1.q = 8'd50;
    #1 $display("nonblocking, made before the force: %0d %0d", b1.q, b2.q);
    vif = b1;
    vif.q <= 8'd11;
    vif = b2;
    vif.q <= 8'd11;
    #1 $display("nonblocking, made during the force: %0d %0d", b1.q, b2.q);

    release b1.q;
    vif = b1;
    vif.stage(8'd20);
    vif = b2;
    vif.stage(8'd20);
    force b1.q = 8'd50;
    #1 $display("nonblocking in an interface task, made before the force: %0d %0d", b1.q, b2.q);
    vif = b1;
    vif.stage(8'd21);
    vif = b2;
    vif.stage(8'd21);
    #1 $display("nonblocking in an interface task, made during the force: %0d %0d", b1.q, b2.q);

    release b1.q;
    d1.stage(8'd30);
    d2.stage(8'd30);
    force b1.q = 8'd50;
    #1 $display("nonblocking in a package class, made before the force: %0d %0d", b1.q, b2.q);
    d1.stage(8'd31);
    d2.stage(8'd31);
    #1 $display("nonblocking in a package class, made during the force: %0d %0d", b1.q, b2.q);

    vif = b1;
    vif.q = 8'd2;
    vif = b2;
    vif.q = 8'd2;
    #1 $display("blocking: %0d %0d", b1.q, b2.q);
    vif = b1;
    vif.write(8'd3);
    vif = b2;
    vif.write(8'd3);
    #1 $display("blocking in an interface task: %0d %0d", b1.q, b2.q);
    d1.write(8'd4);
    d2.write(8'd4);
    #1 $display("blocking in a package class: %0d %0d", b1.q, b2.q);
    clk = 1'b1;
    #1 $display("interface process: %0d %0d", b1.q, b2.q);
    release b1.q;
    vif = b1;
    vif.q = 8'd5;
    #1 $display("released and written: %0d %0d", b1.q, b2.q);

    vif = b1;
    vif.r <= 8'd1;
    vif = b2;
    vif.r <= 8'd1;
    assign b1.r = 8'd60;
    #1 $display("nonblocking, made before the assign: %0d %0d", b1.r, b2.r);
    vif = b1;
    vif.r = 8'd7;
    vif = b2;
    vif.r = 8'd7;
    #1 $display("blocking, made during the assign: %0d %0d", b1.r, b2.r);
    deassign b1.r;
    vif = b1;
    vif.r = 8'd8;
    #1 $display("deassigned and written: %0d %0d", b1.r, b2.r);
  end
endmodule
