// 10.6.2: a force overrides a procedural assignment until the release. A built-in that assigns to
// a variable makes one: $cast (6.24.2), get and peek (15.4.5 to 15.4.8), std::randomize (18.12),
// the seed of $random and of the distribution functions (20.14).
module t;
  int x;
  mailbox #(int) box = new;
  initial begin
    box.put(1);
    box.put(2);
    force x = 7;
    $cast(x, 42);
    $display("$cast %0d", x);
    box.peek(x);
    $display("peek %0d", x);
    void'(box.try_peek(x));
    $display("try_peek %0d", x);
    box.get(x);
    $display("get %0d", x);
    void'(box.try_get(x));
    $display("try_get %0d left %0d", x, box.num());
    void'(std::randomize(x));
    $display("randomize %0d", x);
    void'($random(x));
    $display("$random %0d", x);
    void'($dist_uniform(x, 0, 9));
    $display("$dist_uniform %0d", x);
    release x;
    $cast(x, 42);
    $display("released %0d", x);
  end
endmodule
