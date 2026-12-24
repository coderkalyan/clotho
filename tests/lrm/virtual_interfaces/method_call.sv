// A subroutine called through a handle works on the represented instance.
interface counter;
  int n = 0;

  function int add(int k);
    n += k;
    return n;
  endfunction

  task get(output int r);
    r = n;
  endtask
endinterface

module top;
  counter a();
  counter b();
  virtual counter v;
  int r;

  initial begin
    for (int i = 0; i < 4; i++) begin
      if (i % 2 == 0) v = a;
      else v = b;
      r = v.add(i + 1);
      $display("add %0d", r);
    end
    v.get(r);
    $display("get %0d", r);
  end
endmodule
