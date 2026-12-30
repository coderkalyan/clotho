// 18.3, 18.4: 4-state elements start as x and are drawn as 2-state values;
// an element of a multidimensional packed type is drawn over its whole width.
module top;
  typedef logic [1:0][35:0] word_t;

  class C;
    rand word_t d[];
    rand logic [3:0] q[$];
  endclass

  C p = new;
  bit [71:0] ones[4], zeros[4];
  int ok, unknown_d, unknown_q, full;

  task count_unknown();
    unknown_d = 0;
    unknown_q = 0;
    foreach (p.d[i]) if ($isunknown(p.d[i])) unknown_d++;
    foreach (p.q[i]) if ($isunknown(p.q[i])) unknown_q++;
  endtask

  initial begin
    p.d = new[4];
    p.q.push_back(4'bxxxx);
    p.q.push_back(4'b01xz);
    p.q.push_back(4'bzzzz);
    count_unknown();
    $display("before: d=%0d q=%0d", unknown_d, unknown_q);

    ok = p.randomize();
    count_unknown();
    $display("after: ok=%0d d=%0d q=%0d", ok, unknown_d, unknown_q);

    repeat (64) begin
      void'(p.randomize());
      for (int i = 0; i < 4; i++) begin
        ones[i] |= p.d[i];
        zeros[i] |= ~p.d[i];
      end
    end
    for (int i = 0; i < 4; i++) if (&(ones[i] & zeros[i])) full++;
    $display("full=%0d", full);
  end
endmodule
