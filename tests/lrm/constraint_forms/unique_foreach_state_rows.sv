// Each iteration's group has the elements of its own row (18.5.4, 18.5.7.1).
module t;
  class C;
    bit [2:0] q[$][2];
    rand bit [2:0] x;
    constraint k { foreach (q[i]) unique { x, q[i] }; x < 5; }
  endclass
  C c;
  int seen[8];
  initial begin
    c = new;
    c.q = '{'{0, 1}, '{2, 3}};
    repeat (200) begin
      void'(c.randomize());
      seen[c.x]++;
    end
    foreach (seen[i]) if (seen[i]) $display("x %0d", i);
  end
endmodule
