// 18.4: every element of a rand queue is randomized over its whole range,
// whichever end it was added at, and the queue is not resized.
module top;
  class C;
    rand int q[$];
  endclass

  C p = new;
  int ones[6], zeros[6];
  int oks, sizes, full;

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
    end
    for (int i = 0; i < 6; i++) if ((ones[i] & zeros[i]) == -1) full++;
    $display("oks=%0d sizes=%0d full=%0d", oks, sizes, full);
  end
endmodule
