interface class Getter;
  pure virtual function int get();
endclass

class One implements Getter;
  virtual function int get();
    return 1;
  endfunction
endclass

class Two implements Getter;
  virtual function int get();
    return 2;
  endfunction
endclass

module top;
  Getter h [2];
  One a;
  Two b;
  initial begin
    $display("%b", h[0] == null);
    a = new;
    b = new;
    h[0] = a;
    h[1] = b;
    $display("%0d %0d", h[0].get(), h[1].get());
  end
endmodule
