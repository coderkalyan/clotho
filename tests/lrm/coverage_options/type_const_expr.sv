// 19.7.1: in the definition a type option takes any constant expression, so one with
// parameters and a constant function, and a string parameter as comment. A procedural
// assignment takes any expression. The covergroups of two module instances are two types.
module sub #(parameter int P = 1, parameter string C = "none");
  function automatic int plus_ten(int n);
    return n + 10;
  endfunction
  bit x;
  string s;
  covergroup cg;
    type_option.weight = P * 2 + 1;
    type_option.comment = C;
    a: coverpoint x { type_option.goal = plus_ten(P); }
  endgroup
  cg g;
  initial begin
    g = new;
    s = " late";
    #P;
    $display("P=%0d weight=%0d", P, cg::type_option.weight);
    $display("P=%0d point goal=%0d", P, cg::a::type_option.goal);
    $display("P=%0d comment=%s", P, cg::type_option.comment);
    cg::type_option.comment = {C, s};
    $display("P=%0d assigned comment=%s", P, cg::type_option.comment);
  end
endmodule

module t;
  sub #(1, "one") s1();
  sub #(2, "two") s2();
endmodule
