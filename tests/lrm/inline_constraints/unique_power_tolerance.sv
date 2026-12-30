// A block takes unique, ** and both kinds of tolerance range, also with operands of the
// calling scope (11.4.13, 18.5, 18.5.4, 18.7.1).
module t;
  class C;
    rand bit [7:0] a, b, c, p, around, near;
  endclass

  initial begin
    automatic C o = new;
    int base = 3, exp = 4, centre = 100, step = 2, percent = 10;
    int bad = 0;
    repeat (50) begin
      if (!o.randomize() with {
            unique {a, b, c};
            a inside {[0:2]};
            b inside {[0:2]};
            c inside {[0:2]};
            p == local::base ** local::exp;
            around inside {[local::centre +/- local::step]};
            near inside {[local::centre +%- local::percent]};
          })
        bad++;
      if (o.a == o.b || o.b == o.c || o.a == o.c || o.a > 2 || o.b > 2 || o.c > 2) bad++;
      if (o.p != 81 || o.around < 98 || o.around > 102 || o.near < 90 || o.near > 110) bad++;
    end
    $display("bad %0d", bad);
  end
endmodule
