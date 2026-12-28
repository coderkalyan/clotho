// One expression with && checks the size but does not set it, because the
// expression refers to an element (LRM_NOTES 272). Two constraints set the size and
// then a[0].
module top;
  class One;
    rand int a[];
    constraint c { a.size() == 3 && a[0] == 5; }
  endclass

  class Two;
    rand int a[];
    constraint c { a.size() == 3; a[0] == 5; }
  endclass

  One one;
  Two two;
  int ok;

  initial begin
    one = new;
    one.a = '{1, 1, 1};
    ok = one.randomize();
    $display("one, size 3: ok=%0d size=%0d a[0]=%0d", ok, one.a.size(), one.a[0]);
    one.a = '{1, 1};
    ok = one.randomize();
    $display("one, size 2: ok=%0d size=%0d a[0]=%0d", ok, one.a.size(), one.a[0]);
    two = new;
    two.a = '{1, 1};
    ok = two.randomize();
    $display("two, size 2: ok=%0d size=%0d a[0]=%0d", ok, two.a.size(), two.a[0]);
  end
endmodule
