// 18.4: every element of a rand queue is randomized over its whole range,
// whichever end it was added at, the queue is not resized, and the elements are
// drawn apart: over the calls, each bit of the difference of two neighbours is both 1 and 0.
module top;
  class C;
    rand int q[$];
  endclass

  C p = new;
  int ones[6], zeros[6];
  int diff_ones[5], diff_zeros[5];
  int oks, sizes, full, distinct;

  initial begin
    repeat (4) p.q.push_back(0);
    repeat (3) p.q.push_front(0);
    void'(p.q.pop_back());

    repeat (64) begin
      oks += p.randomize();
      if (p.q.size() == 6) sizes++;
      for (int i = 0; i < 6; i++) begin
        ones[i] |= p.q[i];
        zeros[i] |= ~p.q[i];
      end
      for (int i = 0; i < 5; i++) begin
        diff_ones[i] |= p.q[i] ^ p.q[i + 1];
        diff_zeros[i] |= ~(p.q[i] ^ p.q[i + 1]);
      end
    end
    for (int i = 0; i < 6; i++) if ((ones[i] & zeros[i]) == -1) full++;
    for (int i = 0; i < 5; i++) if ((diff_ones[i] & diff_zeros[i]) == -1) distinct++;
    $display("oks=%0d sizes=%0d full=%0d distinct=%0d", oks, sizes, full, distinct);
  end
endmodule
