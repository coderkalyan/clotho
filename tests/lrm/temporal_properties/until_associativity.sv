// Table 16-3: until is right associative, so a until b until c is
// a until (b until c): once a has ended, b lasts until c.
module top;
  bit clk, start, a, b, c;
  int pass, fail;

  property p;
    a until b until c;
  endproperty

  assert property (@(posedge clk) start |-> p) else fail++;
  cover property (@(posedge clk) start and p) pass++;

  // Leftmost bit first, one bit per tick. The attempt starts at the first.
  task run(string what, bit [0:7] a_trace, bit [0:7] b_trace, bit [0:7] c_trace);
    pass = 0;
    fail = 0;
    for (int i = 0; i < 8; i++) begin
      start = (i == 0);
      a = a_trace[i];
      b = b_trace[i];
      c = c_trace[i];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("%s: pass=%0d fail=%0d", what, pass, fail);
  endtask

  initial begin
    run("a, then b until c", 8'b1000_0000, 8'b0110_0000, 8'b0001_0000);
    run("a and b take turns until c", 8'b1010_0000, 8'b0101_0000, 8'b0000_1000);
    $finish;
  end
endmodule
