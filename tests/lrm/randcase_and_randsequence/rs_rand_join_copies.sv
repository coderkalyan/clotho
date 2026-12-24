// 18.17.5, 18.17.7, 13.3: under rand join, an inout argument is copied in at the
// beginning of its production and out at the end, not between its elements. A
// queue argument is one copy for all elements of the production.
module top;
  typedef int int_queue[$];

  int v;
  int_queue q;
  int inout_right, changed_early, copy_right;

  initial begin
    q.push_back(1);
    q.push_back(2);
    q.push_back(3);
    repeat (100) begin
      v = 5;
      randsequence (main)
        main               : rand join bump(v) grow(q) ;
        bump (inout int x) : { x = x + 1; }
                             { x = x * 10; if (v != 5) changed_early++; }
                           ;
        grow (int_queue z) : { z.push_back(99); }
                             { if (z.size() == 4 && z[3] == 99) copy_right++; }
                           ;
      endsequence
      if (v == 60)
        inout_right++;
    end
    $display("inout right: %0d", inout_right);
    $display("inout copied out early: %0d", changed_early);
    $display("queue copy right: %0d", copy_right);
    $display("queue of the caller: %0d elements", q.size());
  end
endmodule
