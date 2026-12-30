// 10.10.2, 10.10.3: braces assigned to an array of strings give elements; braces nested inside them join a string.
module top;
  typedef string T_SQ [$];
  string hello = "hello";
  string SA [2];
  string S1 = "S1";
  string S2 = "S2";
  T_SQ SQ;
  initial begin
    SA = {hello, " world"};
    $display("[%s] [%s]", SA[0], SA[1]);
    SQ = '{"element 0", "element 1"};
    SQ = {S1, SQ, {"element 3 is ", S2}};
    $write("string item %0d:", SQ.size());
    foreach (SQ[i]) $write(" [%s]", SQ[i]);
    $write("\n");
    SQ = {S1, T_SQ'{"element 3 is ", S2}};
    $write("array item %0d:", SQ.size());
    foreach (SQ[i]) $write(" [%s]", SQ[i]);
    $write("\n");
  end
endmodule
