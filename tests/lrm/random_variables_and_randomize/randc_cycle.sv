// 18.4.2: a randc variable takes every value of its range once per iteration,
// and a new iteration starts by itself. 8 bits is the least supported limit.
// Each iteration is a new random permutation: not a count by a fixed step, and
// not the one before. A correct simulator fails with probability below 1e-500.
class C;
  randc bit [7:0] c;
endclass

module top;
  C p = new;
  bit [7:0] order [2][256];
  bit seen [256];
  bit [7:0] step, first_step;
  int ok, repeats, fixed_steps, same;

  initial begin
    for (int pass = 0; pass < 2; pass++) begin
      ok = 0;
      repeats = 0;
      foreach (seen[i]) seen[i] = 0;
      for (int i = 0; i < 256; i++) begin
        ok += p.randomize();
        order[pass][i] = p.c;
        if (seen[p.c]) repeats++;
        seen[p.c] = 1;
      end
      $display("pass %0d: ok=%0d repeats=%0d", pass, ok, repeats);
    end
    first_step = order[0][1] - order[0][0];
    for (int i = 1; i < 256; i++) begin
      step = order[0][i] - order[0][i - 1];
      if (step == first_step) fixed_steps++;
    end
    for (int i = 0; i < 256; i++)
      if (order[0][i] == order[1][i]) same++;
    $display("counts by a fixed step: %0d", fixed_steps == 255);
    $display("second pass in the same order: %0d", same == 256);
  end
endmodule
