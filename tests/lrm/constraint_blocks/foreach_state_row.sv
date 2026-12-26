// 18.5.7.1: each element is constrained by its own row of a state table.
module t;
  class C;
    rand bit [3:0] x[2];
    bit [3:0] tbl[2][2] = '{'{1, 2}, '{11, 12}};
    constraint k { foreach (x[i]) x[i] inside {tbl[i]}; }
  endclass

  C c;
  int ok, bad;

  initial begin
    c = new;
    repeat (50) begin
      ok += c.randomize();
      foreach (c.x[i]) if (c.x[i] != c.tbl[i][0] && c.x[i] != c.tbl[i][1]) bad++;
    end
    $display("ok=%0d bad=%0d", ok, bad);
  end
endmodule
