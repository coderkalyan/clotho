// The synchronous testbench modport of 25.9.2: tasks drive, wait on and
// synchronize to the clocking block that the modport lists.
interface A_Bus (input logic clk);
  wire req, gnt;

  clocking sb @(posedge clk);
    input gnt;
    output req;
  endclocking

  modport DUT (input clk, req, output gnt);
  modport STB (clocking sb);
endinterface

module dev (A_Bus.DUT b);
  logic g = 0;
  assign b.gnt = g;
  always @(posedge b.clk) g <= b.req;
endmodule

module top;
  typedef virtual A_Bus.STB SYNCTB;
  logic clk = 0;
  A_Bus b1(clk);
  A_Bus b2(clk);
  dev d1(b1);
  dev d2(b2);

  initial repeat (5) begin
    #5 clk = 1;
    #5 clk = 0;
  end

  task request(SYNCTB s);
    s.sb.req <= 1;
  endtask

  task wait_grant(SYNCTB s);
    wait (s.sb.gnt == 1);
  endtask

  task next_cycle(SYNCTB s);
    @(s.sb);
  endtask

  initial begin
    request(b2);
    wait_grant(b2);
    $display("granted at %0d", $time);
    #1 next_cycle(b2);
    $display("next cycle at %0d", $time);
    $display("req %b %b", b1.req, b2.req);
  end
endmodule
