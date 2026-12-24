// 18.17.5: rand join interleaves the elements of each production list and never
// splits one. A code block is an element, also the one after a weight. A
// repeat is one element.
module top;
  bit [31:0] s;
  int seen[bit [31:0]];

  initial begin
    repeat (400) begin
      s = 0;
      randsequence (main)
        main : rand join s1 s2 ;
        s1   : { s = {s[23:0], "a"}; } { s = {s[23:0], "b"}; } ;
        s2   : repeat (2) c ;
        c    : { s = {s[23:0], "c"}; } ;
      endsequence
      seen[s] = 1;
    end
    $display("blocks and repeat: %0d orders, abcc %0d, accb %0d, ccab %0d", seen.num(),
             seen.exists("abcc"), seen.exists("accb"), seen.exists("ccab"));

    seen.delete();
    repeat (400) begin
      s = 0;
      randsequence (main)
        main : rand join s1 s2 ;
        s1   : a := 1 { s = {s[23:0], "b"}; } ;
        s2   : c ;
        a    : { s = {s[23:0], "a"}; } ;
        c    : { s = {s[23:0], "c"}; } ;
      endsequence
      seen[s] = 1;
    end
    $display("block after a weight: %0d orders, abc %0d, acb %0d, cab %0d", seen.num(),
             seen.exists("abc"), seen.exists("acb"), seen.exists("cab"));
  end
endmodule
