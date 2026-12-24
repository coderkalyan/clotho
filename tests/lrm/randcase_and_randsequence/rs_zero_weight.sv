// 18.17.1: a weight belongs to its whole production list, and a list with
// weight zero is not generated.
module top;
  int a_count, b_count, c_count, d_count;

  initial begin
    repeat (200)
      randsequence (pick)
        pick : a b := 0 | c := 1 | d := 0 ;
        a    : { a_count++; } ;
        b    : { b_count++; } ;
        c    : { c_count++; } ;
        d    : { d_count++; } ;
      endsequence
    $display("a %0d, b %0d, c %0d, d %0d", a_count, b_count, c_count, d_count);
  end
endmodule
