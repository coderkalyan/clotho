// 8.25: each instance of a module that declares a generic class has its own generic
// class, with its own specializations.
module m;
  class G #(int N = 1);
    static int hits = 0;
    static function int hit();
      hits++;
      return hits;
    endfunction
  endclass
  task run(string who);
    $display("%s %0d", who, G#(9)::hit());
  endtask
endmodule

module t;
  m a();
  m b();
  initial begin
    a.run("a");
    a.run("a");
    b.run("b");
    a.run("a");
  end
endmodule
