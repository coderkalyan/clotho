// 18.17.6: return aborts the production whose code block executes it, and
// generation goes on with the next production.
module top;
  initial
    for (int flag = 0; flag < 3; flag++) begin
      $write("flag %0d:", flag);
      randsequence ()
        main : p1 p2 ;
        p1   : a b c ;
        p2   : a { if (flag == 1) return; } b c ;
        a    : { $write(" A"); } ;
        b    : { if (flag == 2) return; $write(" B"); } ;
        c    : { $write(" C"); } ;
      endsequence
      $write("\n");
    end
endmodule
