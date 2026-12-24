// An empty argument after the descriptor or the output variable gives one space.
module empty_arguments;
  integer f;
  string s;

  task show(string name);
    integer r, ch;
    r = $fopen(name, "r");
    $write("[");
    ch = $fgetc(r);
    while (ch != -1) begin
      $write("%c", ch[7:0]);
      ch = $fgetc(r);
    end
    $display("]");
    $fclose(r);
  endtask

  initial begin
    f = $fopen("file_output_and_string_formatting_empty_arguments.txt", "w");
    $fdisplay(f, "a", , "b");
    $fwrite(f, , "c", );
    $fclose(f);
    show("file_output_and_string_formatting_empty_arguments.txt");
    $swrite(s, , "d", , "e", );
    $display("[%s]", s);
  end
endmodule
