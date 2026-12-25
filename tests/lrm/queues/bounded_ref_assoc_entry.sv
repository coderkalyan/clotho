// 7.10.5, 13.5.2: a bounded queue that is an entry of an associative array keeps its
// bound when it is passed to an unbounded ref formal.
module top;
  int aa[string][$:2];

  function automatic void push_three(ref int f[$]);
    for (int i = 1; i <= 3; i++) f.push_back(i);
  endfunction

  initial begin
    aa["k"] = {9};
    push_three(aa["k"]);
    $display("%0d: %0d %0d %0d", aa["k"].size(), aa["k"][0], aa["k"][1], aa["k"][2]);
  end
endmodule
