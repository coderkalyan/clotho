// 16.4.1, 16.4.2, 16.4.3: each form runs twice at time 1, before and after the nonblocking
// update of b, and reports only the second result.
module top;
  bit a, b, q;
  int passes [4], fails [4];
  task automatic count(int form, bit ok);
    if (ok) passes[form]++;
    else fails[form]++;
  endtask
  task clear();
    passes = '{default: 0};
    fails = '{default: 0};
  endtask
  task show(int t);
    $display("time %0d, always_comb: %0d pass, %0d fail", t, passes[0], fails[0]);
    $display("time %0d, always_latch: %0d pass, %0d fail", t, passes[1], fails[1]);
    $display("time %0d, always @, assume: %0d pass, %0d fail", t, passes[2], fails[2]);
    $display("time %0d, static: %0d pass, %0d fail", t, passes[3], fails[3]);
  endtask

  always_comb begin
    a1: assert #0 (a == b) count(0, 1); else count(0, 0);
  end
  always_latch begin
    if (a) q = b;
    a2: assert #0 (a == b) count(1, 1); else count(1, 0);
  end
  always @(a or b) begin
    a3: assume #0 (a == b) count(2, 1); else count(2, 0);
  end
  a4: assert #0 (a == b) count(3, 1); else count(3, 0);
  always begin
    @(a or b);
    a5: assume final (a == b) $display("@ in the body, assume final: pass");
        else $display("@ in the body, assume final: fail");
  end

  initial begin
    #1 clear();                    // drop the counts of time 0
    a = 1;
    b <= 1;
    #1 show(1);
    clear();
    a = 0;
    #1 show(2);
    $finish;
  end
endmodule
