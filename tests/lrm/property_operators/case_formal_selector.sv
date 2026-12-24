// 16.12.16: the case expression may be a formal argument, as in the LRM's example
// p_delay. Each instance selects by its own actual argument.
module case_formal_selector;
  bit clk;
  int n;  // the current tick
  logic [0:4] A = 5'b11000;
  logic [0:4] B = 5'b11010;
  wire a = A[n], b = B[n];
  int pass[3], fail[3];

  property p_delay(logic [1:0] delay);
    case (delay)
      2'd0: a && b;
      2'd1: a ##2 b;
      default: 0;
    endcase
  endproperty

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) p_delay(2'd0)) pass[0]++; else fail[0]++;
  assert property (@(posedge clk) p_delay(2'd1)) pass[1]++; else fail[1]++;
  assert property (@(posedge clk) p_delay(2'b0x)) pass[2]++; else fail[2]++;

  initial begin
    repeat (10) #5 clk = ~clk;
    $display("delay 0: pass %0d fail %0d", pass[0], fail[0]);
    $display("delay 1: pass %0d fail %0d", pass[1], fail[1]);
    $display("delay x: pass %0d fail %0d", pass[2], fail[2]);
    $finish;
  end
endmodule
