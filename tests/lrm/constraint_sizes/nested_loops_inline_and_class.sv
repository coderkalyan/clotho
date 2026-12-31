// A call whose class block and inline block both have nested foreach loops over arrays with a
// random size (18.5.7.1, 18.7). All constraints hold in every call.
module t;
  class C;
    rand bit [7:0] a[];
    rand bit [7:0] b[3];
    constraint sizes { a.size() inside {[1:3]}; }
    constraint differ { foreach (b[i]) foreach (a[j]) a[j] != b[i]; }
  endclass
  C c = new;
  int good;
  bit holds;
  initial begin
    repeat (50) begin
      if (c.randomize() with { foreach (a[i]) foreach (b[j]) a[i] > b[j]; }) begin
        holds = c.a.size() >= 1 && c.a.size() <= 3;
        foreach (c.a[i]) foreach (c.b[j]) holds &= c.a[i] > c.b[j];
        good += int'(holds);
      end
    end
    $display("%0d", good);
  end
endmodule
