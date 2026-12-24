// 16.12.2, 40.5.2: the attempt from the last tick is still undecided when the
// simulation ends, and $finish does not decide it, whatever the strength of the
// sequence. The attempts from the first two ticks pass and fail.
module top;
  bit clk;
  bit done;
  logic b, c;
  int n_pass [5], n_fail [5];
  string names [5] = '{"assert", "assume", "weak", "strong", "cover"};

  bit [0:2] bs = 3'b101;
  bit [0:2] cs = 3'b010;

  property b_then_c;
    b ##1 c;
  endproperty

  function automatic void decided(int i, bit ok);
    if (done)
      $display("%s: %s at the end", names[i], ok ? "pass" : "fail");
    else if (ok)
      n_pass[i]++;
    else
      n_fail[i]++;
  endfunction

  a0: assert property (@(posedge clk) b_then_c)
    decided(0, 1); else decided(0, 0);
  a1: assume property (@(posedge clk) b_then_c)
    decided(1, 1); else decided(1, 0);
  a2: assert property (@(posedge clk) weak(b ##1 c))
    decided(2, 1); else decided(2, 0);
  a3: assert property (@(posedge clk) strong(b ##1 c))
    decided(3, 1); else decided(3, 0);
  c4: cover property (@(posedge clk) 1'b1 #-# b_then_c)
    decided(4, 1);

  initial begin
    for (int t = 0; t < 3; t++) begin
      b = bs[t];
      c = cs[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    done = 1;
    for (int i = 0; i < 5; i++)
      $display("%s: pass %0d fail %0d", names[i], n_pass[i], n_fail[i]);
    $finish;
  end
endmodule
