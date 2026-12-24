// A property that initializes an option is read when the covergroup is
// created; changing it later has no effect.
module top;
  class C;
    int n;
    covergroup cg;
      option.weight = n;
    endgroup
    function new();
      n = 3;
      cg = new;
      n = 5;
    endfunction
  endclass
  C o;
  initial begin
    o = new;
    $display("%0d", o.cg.option.weight);
  end
endmodule
