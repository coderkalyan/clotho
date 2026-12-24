// Concurrent calls of one task each wait on the instance they were given.
interface bus;
  logic clk = 0;
endinterface

module top;
  bus a();
  bus b();

  task automatic follow(virtual bus v, int id);
    @(posedge v.clk);
    $display("%0d at %0d", id, $time);
  endtask

  initial #10 a.clk = 1;
  initial #5 b.clk = 1;

  initial
    fork
      follow(a, 1);
      follow(b, 2);
    join
endmodule
