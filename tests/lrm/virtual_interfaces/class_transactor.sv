// The transactor of 25.9: each object drives and waits on its own instance.
interface SBus;
  logic req, grant;
endinterface

class SBusTransactor;
  virtual SBus bus;

  function new(virtual SBus s);
    bus = s;
  endfunction

  task request();
    bus.req <= 1'b1;
  endtask

  task wait_for_bus();
    @(posedge bus.grant);
  endtask
endclass

module dev #(parameter int D = 1) (SBus s);
  initial s.grant = 0;
  always @(posedge s.req) #D s.grant = 1;
endmodule

module top;
  SBus s[1:4] ();
  dev #(40) d1(s[1]);
  dev #(30) d2(s[2]);
  dev #(20) d3(s[3]);
  dev #(10) d4(s[4]);

  initial begin
    SBusTransactor t[1:4];
    t[1] = new(s[1]);
    t[2] = new(s[2]);
    t[3] = new(s[3]);
    t[4] = new(s[4]);
    #1;
    for (int i = 1; i <= 4; i++) begin
      automatic int k = i;
      fork
        begin
          t[k].request();
          t[k].wait_for_bus();
          $display("%0d granted at %0d", k, $time);
        end
      join_none
    end
  end
endmodule
