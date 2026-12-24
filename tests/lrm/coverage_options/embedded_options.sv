// 19.7.1, 19.4: the type of an embedded covergroup is anonymous, so its type_option is
// reached only through an object. It is shared by the objects; option is not.
module t;
  class holder;
    bit x;
    covergroup cv;
      a: coverpoint x;
    endgroup
    function new();
      cv = new;
    endfunction
  endclass
  holder o1, o2;
  initial begin
    o1 = new;
    o2 = new;
    o1.cv.type_option.goal = 80;
    o1.cv.option.goal = 70;
    $display("o2 type goal=%0d", o2.cv.type_option.goal);
    $display("o1 goal=%0d", o1.cv.option.goal);
    $display("o2 goal=%0d", o2.cv.option.goal);
  end
endmodule
