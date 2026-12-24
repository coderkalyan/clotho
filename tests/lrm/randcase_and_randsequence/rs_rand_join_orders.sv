// 18.17.5: rand join interleaves two or more sequences at random and keeps the
// order within each. A B, C D and E have thirty interleavings.
module top;
  bit [39:0] s;
  bit [4:0] got;
  int tokens, wrong;
  int seen[bit [39:0]];

  initial begin
    repeat (3000) begin
      s = 0;
      got = 0;
      tokens = 0;
      randsequence (main)
        main : rand join s1 s2 s3 ;
        s1   : a b ;
        s2   : c d ;
        s3   : e ;
        a    : { s = {s[31:0], "A"}; got[0] = 1; tokens++; } ;
        b    : { if (!got[0]) wrong++; s = {s[31:0], "B"}; got[1] = 1; tokens++; } ;
        c    : { s = {s[31:0], "C"}; got[2] = 1; tokens++; } ;
        d    : { if (!got[2]) wrong++; s = {s[31:0], "D"}; got[3] = 1; tokens++; } ;
        e    : { s = {s[31:0], "E"}; got[4] = 1; tokens++; } ;
      endsequence
      if (tokens != 5 || got != 5'b11111)
        wrong++;
      seen[s] = 1;
    end
    $display("wrong: %0d", wrong);
    $display("interleavings seen: %0d", seen.num());
  end
endmodule
