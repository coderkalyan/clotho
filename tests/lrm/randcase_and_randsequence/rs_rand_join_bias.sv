// 18.17.5: the expression of rand join says how length affects the choice of a
// sequence at each step. After one item of a sequence, that sequence is the
// shorter one, so A B C D and C D A B are more than half of the results for
// 0.0 and less than half for 1.0. The integer 1 is the number 1.0. By default
// length has no effect, and they are half.
module top;
  bit [31:0] s;
  int together;

  task run(input int kind, input real bias);
    together = 0;
    repeat (20000) begin
      randsequence (main)
        main     : case (kind) 0 : neutral ; 1 : biased ; 2 : integral ; endcase ;
        neutral  : rand join s1 s2 ;
        biased   : rand join (bias) s1 s2 ;
        integral : rand join (1) s1 s2 ;
        s1       : a b ;
        s2       : c d ;
        a        : { s = {s[23:0], "A"}; } ;
        b        : { s = {s[23:0], "B"}; } ;
        c        : { s = {s[23:0], "C"}; } ;
        d        : { s = {s[23:0], "D"}; } ;
      endsequence
      if (s == "ABCD" || s == "CDAB")
        together++;
    end
  endtask

  initial begin
    run(1, 0.0);
    if (together > 10500)
      $display("0.0: shortest first");
    else
      $display("0.0: %0d of 20000 finish a sequence at once", together);

    run(1, 1.0);
    if (together < 9500)
      $display("1.0: longest first");
    else
      $display("1.0: %0d of 20000 finish a sequence at once", together);

    run(2, 0.0);
    if (together < 9500)
      $display("1: longest first");
    else
      $display("1: %0d of 20000 finish a sequence at once", together);

    run(0, 0.0);
    if (together > 9500 && together < 10500)
      $display("default: no priority");
    else
      $display("default: %0d of 20000 finish a sequence at once", together);
  end
endmodule
