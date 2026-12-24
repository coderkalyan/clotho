// 20.11, Table 20-6: 2 selects simple, 4 observed deferred and 8 final deferred immediate assertions.
module top;
  bit v = 1;
  int mask, simple_n, observed_n;

  function void observed_passed;
    observed_n++;
  endfunction

  initial begin
    for (int i = 1; i < 4; i++) begin
      mask = 1 << i;
      $assertcontrol(3, 14);
      $assertcontrol(4, mask);
      simple_n = 0;
      observed_n = 0;
      a1: assert (v) simple_n++;
      a2: assert #0 (v) observed_passed();
      a3: assert final (v) $display("type %0d off: final ran", mask);
      #1 $display("type %0d off: simple %0d, observed %0d", mask, simple_n, observed_n);
    end
  end
endmodule
