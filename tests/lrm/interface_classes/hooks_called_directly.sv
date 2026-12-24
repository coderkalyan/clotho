interface class I;
endclass

class C implements I;
  function void pre_randomize();
    $display("C pre");
  endfunction
  function void post_randomize();
    $display("C post");
  endfunction
endclass

module top;
  C c;
  I i;
  initial begin
    c = new;
    i = c;
    i.pre_randomize();
    i.post_randomize();
  end
endmodule
