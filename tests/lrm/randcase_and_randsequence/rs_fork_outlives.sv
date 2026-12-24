// 18.17, 6.21: the scopes of a production and its code blocks live as long as a
// process forked in them, also after the randsequence has ended.
module top;
  time start;

  initial begin
    $display("in sequence");
    start = $time;
    randsequence (main)
      main      : p(1) p(2) ;
      p (int n) : {
                    int k = n * 10;
                    fork
                      #(3 * n) $display("n=%0d k=%0d at %0d", n, k, $time - start);
                    join_none
                  } ;
    endsequence
    $display("next statement at %0d", $time - start);

    #10;
    $display("joined");
    start = $time;
    randsequence (main)
      main      : rand join p(1) p(2) ;
      p (int n) : {
                    int k = n * 10;
                    fork
                      #(3 * n) $display("n=%0d k=%0d at %0d", n, k, $time - start);
                    join_none
                  } ;
    endsequence
    $display("next statement at %0d", $time - start);
  end
endmodule
