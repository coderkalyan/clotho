// 16.12.10, 16.12.11, 16.12.13: these operators first align to the nearest tick
// of their clock, which may be the current time step, and count from there.
module top;
  bit c1, c2, start, a;
  int f_next, f_zero, f_always, f_eventually;

  assert property (@(posedge c1) start |-> @(posedge c2) nexttime a) else f_next++;
  assert property (@(posedge c1) start |-> @(posedge c2) s_nexttime [0] a) else f_zero++;
  assert property (@(posedge c1) start |-> @(posedge c2) always [1:2] a) else f_always++;
  assert property (@(posedge c1) start |-> @(posedge c2) s_eventually [1:2] a) else f_eventually++;

  // A tick of c1 starts the attempts. a_trace has one bit per tick of c2, the
  // first of which comes together with that tick of c1 or after it.
  task run(string what, bit together, bit [0:4] a_trace);
    f_next = 0;
    f_zero = 0;
    f_always = 0;
    f_eventually = 0;
    start = 1;
    a = together ? a_trace[0] : !a_trace[0];
    #5 c1 = 1;
    if (together) c2 = 1;
    #5 c1 = 0;
    c2 = 0;
    start = 0;
    for (int i = (together ? 1 : 0); i < 5; i++) begin
      a = a_trace[i];
      #5 c2 = 1;
      #5 c2 = 0;
    end
    $display("%s, failures: nexttime=%0d s_nexttime[0]=%0d always=%0d s_eventually=%0d",
             what, f_next, f_zero, f_always, f_eventually);
  endtask

  initial begin
    run("after c1, 01100", 1'b0, 5'b01100);
    run("after c1, 11000", 1'b0, 5'b11000);
    run("after c1, 10000", 1'b0, 5'b10000);
    run("after c1, 00100", 1'b0, 5'b00100);
    run("with c1, 01000", 1'b1, 5'b01000);
    run("with c1, 10100", 1'b1, 5'b10100);
    $finish;
  end
endmodule
