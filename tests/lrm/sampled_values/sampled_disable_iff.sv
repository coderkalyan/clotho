// 16.9.3, 16.12: a disable condition uses current values, except inside
// $sampled, which gives the value from the Preponed region of the time step.
module sampled_disable_iff;
  bit clk = 0;
  bit inc = 1;
  bit [1:0] cnt = 0;

  bit ran_eq, ran_mixed;

  always @(posedge clk) if (inc) cnt <= cnt + 2'd1;

  cover property (@(posedge clk) disable iff ($sampled(cnt == 2'd2)) 1'b1)
    ran_eq = 1;
  // Disabled at exactly the ticks at which cnt changes.
  cover property (@(posedge clk) disable iff ($sampled(cnt) != cnt) 1'b1)
    ran_mixed = 1;

  task tick(input int n);
    #5 clk = 1;
    #5 $display("tick %0d: ran_eq=%b ran_mixed=%b", n, ran_eq, ran_mixed);
    {ran_eq, ran_mixed} = '0;
    clk = 0;
  endtask

  initial begin
    tick(1);           // cnt is 0, then 1
    tick(2);           // 1, then 2
    tick(3);           // 2, then 3
    inc = 0; tick(4);  // 3, unchanged
    inc = 1; tick(5);  // 3, then 0
  end
endmodule
