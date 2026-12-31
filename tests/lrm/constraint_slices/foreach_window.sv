// A condition on a loop variable is a guard (18.5.7.1, 18.5.12). It removes the iterations whose
// slice would start before the array, so they cause no error. Every other iteration constrains
// its own three elements, in an array whose size the call chooses.
module t;
  class C;
    rand bit [1:0] d[];
    constraint size { d.size() == 6; }
    constraint c {
      foreach (d[i]) if (i >= 2) d[i - 2 +: 3].sum() with (int'(item)) == 6;
    }
  endclass

  C c;
  bit failed, wrong;

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      for (int i = 2; i < 6; i++)
        if (int'(c.d[i - 2]) + int'(c.d[i - 1]) + int'(c.d[i]) != 6) wrong = 1;
    end
    $display("failed %0d, size %0d, wrong sum %0d", failed, c.d.size(), wrong);
  end
endmodule
