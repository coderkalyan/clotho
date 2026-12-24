// 18.17.5: a nested rand join is the single element of its production list, so
// nothing from outside comes between a and b, which still take either order.
module top;
  bit [31:0] s;
  int seen[bit [31:0]];

  initial begin
    repeat (400) begin
      s = 0;
      randsequence (main)
        main : rand join s1 s2 ;
        s1   : rand join a b ;
        s2   : c ;
        a    : { s = {s[23:0], "a"}; } ;
        b    : { s = {s[23:0], "b"}; } ;
        c    : { s = {s[23:0], "c"}; } ;
      endsequence
      seen[s] = 1;
    end
    $display("%0d orders, abc %0d, bac %0d, cab %0d, cba %0d", seen.num(),
             seen.exists("abc"), seen.exists("bac"), seen.exists("cab"), seen.exists("cba"));
  end
endmodule
