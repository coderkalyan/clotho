// 9.2.2.2: the exemption is for tasks the always_comb calls. Here another process
// assigns y, through a task of its own.
module top;
  int a;
  int y; task t(); y = 1; endtask always_comb y = a; initial t();
endmodule
